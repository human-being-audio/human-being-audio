// SPDX-License-Identifier: GPL-3.0-or-later
// The effects' pages: each cut's shape (its random gain, pan and pitch), the glitch effects, Impact, Texture,
// Resonance and the output. Every picture draws from the function the engine runs (the comb's and the filters'
// responses at the engine's rate, the shapers' and the limiter's transfers, the crusher's steps, the tape's speed
// curve, the cut envelope) or from what the engine reported (the cuts' pans and pitches, the meters).
#include "deck.h"
#include "performance.h"

#include "engine/EngineSettings.h"
#include "engine/Fracture.h"
#include "engine/ImpactEffects.h"

#include <hba/dsp/limiter.h>
#include <hba/dsp/probe.h>
#include <hba/kit/controls.h>
#include <lc/slice_envelope.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

namespace lc::ui {

namespace {

using Cplx = std::complex<double>;

float toDb(double gain) { return static_cast<float>(20.0 * std::log10(std::max(gain, 1.0e-9))); }

double sampleRateOf(const Context& ctx) { return std::max(8000.0, ctx.model.visuals().sampleRate); }

std::vector<hba::kit::GridLine> dbLines(float lo, float hi, float step) {
    std::vector<hba::kit::GridLine> lines;
    for (float v = std::ceil(lo / step) * step; v <= hi + 1.0e-3f; v += step) {
        char b[16];
        std::snprintf(b, sizeof b, "%+.0f", static_cast<double>(v));
        lines.push_back({v, v == 0.0f ? std::string("0 dB") : std::string(b), v == 0.0f});
    }
    return lines;
}

// Audio advances by a new cut every few frames. Keep the captured time scale
// while a handle is down, so a stationary pointer always means the same time.
struct SliceView {
    SliceWave wave;
    double rate = 48000;
    bool frozen = false;
    std::uint64_t captured = 0;
    ParamId rail = ParamId::gate;

    static std::uint64_t controls(const Context& ctx) {
        Key key;
        for (const auto id :
             {ParamId::sliceCurve, ParamId::declick, ParamId::gate, ParamId::sliceAttack, ParamId::sliceRelease})
            key(ctx.model.get(id));
        return key.value();
    }

    float milliseconds(const Context& ctx) const {
        if (wave.cursor.frames > 0)
            return static_cast<float>(wave.cursor.frames * 1000. / rate);
        const auto& v = ctx.model.visuals();
        return static_cast<float>((fourBarGrid(ctx) ? 15000. * v.beatsPerBar : 15000.) / std::max(1., v.bpm));
    }
};

bool envelopeEnabled(const Context& c) {
    if (fourBarGrid(c))
        return true;
    const auto proc = procedureOf(c);
    return proc != Procedure::rush && proc != Procedure::loops &&
           (proc != Procedure::tape || choiceOf(c, ParamId::tapeLayout) != static_cast<int>(TapeLayout::stops));
}

constexpr std::array sliceIds{ParamId::sliceAttack, ParamId::sliceRelease, ParamId::gate};
constexpr std::array sliceLabels{"Attack", "Release", "Gate"};
constexpr std::array sliceRows{.235f, .115f, 0.f};

float edgeOf(const Context& ctx, ParamId id, float ms, bool played) {
    const auto read = [&](ParamId p) { return played ? ctx.model.played(static_cast<int>(p)) : ctx.model.get(p); };
    const float gate = read(ParamId::gate);
    if (id == ParamId::gate)
        return gate;
    if (id == ParamId::sliceRelease)
        return std::max(0.f, gate - read(id) / ms);
    return std::min(gate, read(id) / ms);
}

void drawSlice(visage::Canvas& canvas, Graph& g, Context& ctx, const SliceView& view, bool editing) {
    const auto& t = ctx.theme;
    const auto& cut = view.wave.cursor;
    const float ms = view.milliseconds(ctx);
    const bool live = ctx.model.visuals().slice.cursor.frames > 0 && !view.frozen && !editing;
    const bool enabled = envelopeEnabled(ctx);
    const bool measured = cut.frames > 0;
    const bool actual = measured && !editing && (live || view.captured == SliceView::controls(ctx));
    std::string label = !measured ? "PREVIEW" : view.frozen ? "FROZEN" : editing ? "EDIT" : live ? "LIVE" : "LAST";
    if (measured) {
        if (cut.performance && cut.shaped)
            label += "  ·  " + std::string(choices::gestures[1 + cut.gesture]);
        else if (!cut.shaped)
            label += cut.performance ? "  ·  Clean" : "  ·  Open";
        else
            label += cut.repeat == 0 ? "  ·  Cut" : "  ·  Repeat " + std::to_string(cut.repeat);
    }
    label += "  ·  " + std::to_string(std::lround(ms)) + " ms";
    hba::kit::drawCaption(canvas, g, label);
    const auto x = g.plotX(), w = g.plotW();
    const float top = g.toY(1), base = g.toY(.39f), height = base - top;
    const float one = std::max(1.f, g.px(1.f));
    const auto caption = [&](const std::string& s, float y, float alpha) {
        text(canvas, ctx, s, x, y, w, g.px(16), 11.f, alpha, Weight::medium, visage::Font::kRight);
    };
    caption(!enabled              ? "Envelope bypassed"
            : !actual && measured ? "Envelope preview"
            : fourBarGrid(ctx)    ? "Edited beats only"
                                  : "Cut envelope",
            g.px(1), .72f);
    canvas.setColor(t.inkA(.032f));
    canvas.rectangle(x, top, w, height);
    canvas.setColor(t.inkA(.10f));
    for (int i = 1; i < 4; ++i)
        canvas.rectangle(g.toX(.25f * static_cast<float>(i)), top, one, height);
    if (measured) {
        const float step = w / static_cast<float>(view.wave.peaks.size());
        canvas.setColor(t.inkA(.64f));
        for (std::size_t i = 0; i < view.wave.peaks.size(); ++i) {
            const float h = height * std::min(1.f, view.wave.peaks[i]);
            if (h > 0.f)
                canvas.rectangle(x + step * static_cast<float>(i), base - h, std::max(step, one), h);
        }
        const float head = g.toX(static_cast<float>(cut.age + 1) / static_cast<float>(cut.frames));
        canvas.setColor(t.inkA(live ? .88f : .38f));
        canvas.rectangle(head - one, top, one, height);
    } else {
        text(canvas, ctx, "Play to see the current slice", x, top, w, height, 12, .62f, Weight::medium,
             visage::Font::kCenter);
    }

    if (!actual && !enabled)
        return;
    if (actual && !cut.shaped) {
        canvas.setColor(t.inkA(.28f));
        canvas.rectangle(x, top, w, one);
    } else {
        const int frames =
            measured ? cut.frames : std::max(1, static_cast<int>(std::lround(ms * .001 * sampleRateOf(ctx))));
        const auto samples = [&](ParamId id) {
            return static_cast<int>(std::lround(ctx.model.get(id) * .001 * (measured ? view.rate : sampleRateOf(ctx))));
        };
        const int gate = actual
                             ? cut.gateFrames
                             : static_cast<int>(std::lround(ctx.model.get(ParamId::gate) * static_cast<float>(frames)));
        const int attack = actual ? cut.attackFrames : samples(ParamId::sliceAttack);
        const int release =
            actual ? cut.releaseFrames
                   : std::max(samples(ParamId::sliceRelease), gate < frames ? samples(ParamId::declick) : 0);
        const auto curve = static_cast<SliceCurve>(actual ? cut.curve : choiceOf(ctx, ParamId::sliceCurve));
        std::array<float, 480> points{};
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto age = static_cast<int>(i * static_cast<std::size_t>(frames - 1) / (points.size() - 1));
            points[i] = .39f + .61f * sliceEnvelope(age, attack, release, gate, curve);
        }
        Trace tr;
        tr.set(points, 0, 1);
        tr.draw(canvas, g, Look::light, .39f);
        const auto gx = g.toX(static_cast<float>(gate) / static_cast<float>(frames));
        canvas.setColor(t.accentA(.5f));
        canvas.rectangle(gx - one, top, one, height);
    }
    if (!enabled)
        return;
    for (std::size_t i = 0; i < sliceIds.size(); ++i) {
        const auto y = g.toY(sliceRows[i]);
        const float at = g.toX(edgeOf(ctx, sliceIds[i], ms, false));
        const bool over = g.hoveredPart() == static_cast<int>(i);
        canvas.setColor(t.inkA(over ? .36f : .14f));
        canvas.rectangle(x, y, w, one);
        canvas.setColor(t.accentA(.66f));
        const bool release = sliceIds[i] == ParamId::sliceRelease;
        const float end = release ? g.toX(ctx.model.get(ParamId::gate)) : x;
        canvas.rectangle(std::min(at, end), y, std::abs(at - end), one);
        text(canvas, ctx, sliceLabels[i], x - g.px(65), y - g.px(8), g.px(50), g.px(16), 11.5f, .86f, Weight::medium,
             visage::Font::kRight);
    }
}

void sliceEnvelopePage(Page& p, Context& ctx) {
    const auto enabled = [&ctx] { return envelopeEnabled(ctx); };
    const auto classic = [&ctx] { return !fourBarGrid(ctx) && envelopeEnabled(ctx); };
    p.setRole("Click or drag a rail to shape the sound. Freeze view keeps the slice still while the music plays.");
    p.tokens(ParamId::sliceCurve, "CURVE", 11.f, 12.f).setRelevant(enabled);
    auto& attack = p.valueAt(ParamId::sliceAttack, "ATTACK", 0, 0);
    auto& release = p.valueAt(ParamId::sliceRelease, "RELEASE", 0, 1);
    auto& gate = p.valueAt(ParamId::gate, "GATE", 0, 2);
    for (auto* tape : {&attack, &release, &gate})
        tape->setRelevant(enabled);
    p.valueAt(ParamId::declick, "DE-CLICK", 1, 0);
    p.valueAt(ParamId::repeatDecay, "REPEAT DECAY", 1, 1).setRelevant(classic);
    p.valueAt(ParamId::fillGate, "FILL GATE", 1, 2).setRelevant(classic);
    p.valueAt(ParamId::accent, "ACCENT", 1, 3).setRelevant(classic);
    auto& g = p.display();
    g.setInsets(67.f, 30.f, 12.f, 16.f);
    const auto view = std::make_shared<SliceView>();
    auto& freeze = p.own<hba::kit::TextButton>(ctx, "Freeze view", [view] { view->frozen = !view->frozen; });
    p.place(freeze, kLeftX, 226, 112, 29);
    p.onDraw = [&ctx](visage::Canvas& canvas) {
        canvas.setColor(ctx.theme.inkA(.065f));
        canvas.roundedRectangle(ctx.px(kLeftX), ctx.px(226), ctx.px(112), ctx.px(29), ctx.px(4));
    };
    p.onTick = [&freeze, view] {
        freeze.setEnabled(view->wave.cursor.frames > 0);
        freeze.setActive(view->frozen);
        freeze.setLabel(view->frozen ? "Follow live" : "Freeze view");
        return false;
    };
    const auto editing = [&g] { return g.held(); };
    g.animate = [&ctx, view, editing] {
        const auto& v = ctx.model.visuals();
        if (editing() || view->frozen || v.slice.cursor.frames <= 0)
            return false;
        if (v.slice.cursor == view->wave.cursor && v.slice.peaks == view->wave.peaks && v.sampleRate == view->rate)
            return false;
        view->captured = SliceView::controls(ctx);
        view->wave = v.slice;
        view->rate = sampleRateOf(ctx);
        return true;
    };
    g.watch = [&ctx, view, editing] {
        Key key;
        key(SliceView::controls(ctx));
        key(static_cast<double>(view->milliseconds(ctx)));
        key(view->frozen);
        key(editing());
        key(fourBarGrid(ctx));
        key(envelopeEnabled(ctx));
        key(ctx.model.visuals().slice.cursor.frames > 0);
        return key.asFloat();
    };
    g.onPaint = [&ctx, view, editing](visage::Canvas& canvas, Graph& graph) {
        drawSlice(canvas, graph, ctx, *view, editing());
    };
    const auto pick = [&ctx, view](ParamId id, visage::Point u) {
        const float gateFrac = ctx.model.get(ParamId::gate);
        const float position = std::clamp(u.x, 0.f, 1.f);
        if (id == ParamId::gate) {
            ctx.model.set(id, position);
            return;
        }
        const float edge = std::min(position, gateFrac);
        const float value = (id == ParamId::sliceRelease ? gateFrac - edge : edge) * view->milliseconds(ctx);
        ctx.model.set(id, std::min(value, id == ParamId::sliceRelease ? 200.f : 100.f));
    };
    g.setParts({.at =
                    [enabled](visage::Point u) {
                        if (enabled())
                            for (std::size_t i = 0; i < sliceRows.size(); ++i)
                                if (std::abs(u.y - sliceRows[i]) < .055f)
                                    return static_cast<int>(i);
                        return -1;
                    },
                .press =
                    [&ctx, view, pick](int row, visage::Point u) {
                        view->rail = sliceIds[static_cast<std::size_t>(row)];
                        ctx.settle(view->rail);
                        ctx.model.begin(view->rail);
                        pick(view->rail, u);
                    },
                .drag = [view, pick](visage::Point u) { pick(view->rail, u); },
                .release = [&ctx, view] { ctx.model.end(view->rail); }});
    for (std::size_t i = 0; i < sliceIds.size(); ++i) {
        const auto id = sliceIds[i];
        auto handle = hba::kit::handleX(ctx.model, sliceLabels[i], id);
        handle.shown = enabled;
        handle.grabOnly = true;
        handle.place = [&ctx, id, i, view](bool played) {
            return visage::Point{edgeOf(ctx, id, view->milliseconds(ctx), played), sliceRows[i]};
        };
        handle.pick = [pick, id](visage::Point u) { pick(id, u); };
        g.addHandle(std::move(handle));
    }
}

} // namespace

// Slice: tab 0 is the slice envelope (De-click, Attack, Release, Curve, Repeat Decay, Gate) drawn from the exact
// lc::sliceEnvelope function the engine runs; tab 1 is Scatter (each cut's gain, pan and pitch bounds).

std::unique_ptr<Page> slicePage(Context& ctx, int tab) {
    auto page = std::make_unique<Page>(ctx, "SLICE", [tab] { return std::string(tab == 0 ? "Envelope" : "Scatter"); });
    Page& p = *page;
    p.setTabs({"Envelope", "Scatter"}, [&ctx] { return ctx.sliceTab; }, [&ctx](int i) { ctx.sliceTab = i; });
    if (tab == 0) {
        sliceEnvelopePage(p, ctx);
        return page;
    }

    p.setRole("Each cut's gain, pan and pitch, drawn between these bounds. A block's first cut keeps its pitch.");
    const Axis pan{-1.0f, 1.0f}, pitch{-2400.0f, 2400.0f};
    auto& g = p.display();
    g.setInsets(34.0f, 22.0f, 12.0f, 18.0f);
    g.watch = [&ctx] { return static_cast<float>(forecaster(ctx).key(ctx) % 1000003ull); };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, pan, pitch](visage::Canvas& canvas, Graph& graph) {
        hba::kit::drawCaption(canvas, graph, "PAN ACROSS, PITCH UP  \xc2\xb7  THIS PHRASE'S CUTS");
        hba::kit::drawGrid(
            canvas, graph, pan, {{-1.0f, "L"}, {0.0f, "C", true}, {1.0f, "R"}}, pitch,
            {{-2400.0f, "-24"}, {-1200.0f, "-12"}, {0.0f, "0 st", true}, {1200.0f, "+12"}, {2400.0f, "+24"}});
        const auto played = ctx.model.playedParams();
        const float x0 = graph.toX(pan.unit(std::min(played[ParamId::panMin], played[ParamId::panMax])));
        const float x1 = graph.toX(pan.unit(std::max(played[ParamId::panMin], played[ParamId::panMax])));
        const float y0 = graph.toY(pitch.unit(std::max(played[ParamId::pitchMin], played[ParamId::pitchMax])));
        const float y1 = graph.toY(pitch.unit(std::min(played[ParamId::pitchMin], played[ParamId::pitchMax])));
        const float one = std::max(1.0f, graph.px(1.0f));
        canvas.setColor(ctx.theme.accentA(0.08f));
        canvas.rectangle(x0, y0, std::max(one, x1 - x0), std::max(one, y1 - y0));
        canvas.setColor(ctx.theme.accentA(0.45f));
        canvas.rectangle(x0, y0, std::max(one, x1 - x0), one);
        canvas.rectangle(x0, y1, std::max(one, x1 - x0), one);
        canvas.rectangle(x0, y0, one, std::max(one, y1 - y0));
        canvas.rectangle(x1, y0, one, std::max(one, y1 - y0));
        const auto& picture = forecaster(ctx).now(ctx);
        const auto& phrase = picture.phrase;
        const auto& v = ctx.model.visuals();
        const auto current = v.cutting ? cutAt(phrase, v.position) : std::nullopt;
        for (int i = 0; i < phrase.cutCount; ++i) {
            const auto& c = phrase.cuts[static_cast<std::size_t>(i)];
            const bool forecast = c.block >= picture.planned;
            const float r = graph.px(1.5f + 3.5f * std::clamp(c.amp, 0.0f, 1.25f));
            const float x = graph.toX(pan.unit(c.pan)), y = graph.toY(pitch.unit(c.cents));
            const bool live = (c.flags & kCutLive) != 0;
            canvas.setColor(live ? ctx.theme.inkA(forecast ? 0.25f : 0.7f)
                                 : ctx.theme.accentA(forecast ? 0.3f : 0.85f));
            canvas.circle(x - r, y - r, 2.0f * r);
        }
        if (current) {
            const auto& c = phrase.cuts[static_cast<std::size_t>(*current)];
            const float x = graph.toX(pan.unit(c.pan)), y = graph.toY(pitch.unit(c.cents));
            canvas.setColor(ctx.theme.accent);
            canvas.ring(x - graph.px(10), y - graph.px(10), graph.px(20), graph.px(2));
        }
    };
    g.addHandle(hba::kit::handle(ctx.model, "Low corner", ParamId::panMin, ParamId::pitchMin));
    g.addHandle(hba::kit::handle(ctx.model, "High corner", ParamId::panMax, ParamId::pitchMax));
    p.valueAt(ParamId::panMin, "PAN LEFT", 0, 0);
    p.valueAt(ParamId::panMax, "PAN RIGHT", 1, 0);
    p.valueAt(ParamId::pitchMin, "PITCH LOW", 0, 1);
    p.valueAt(ParamId::pitchMax, "PITCH HIGH", 1, 1);
    p.valueAt(ParamId::ampMin, "GAIN LOW", 0, 2);
    p.valueAt(ParamId::ampMax, "GAIN HIGH", 1, 2);
    return page;
}

static void glitchTabs(Page& p, Context& ctx) {
    p.setTabs(
        {"Crush + Comb", "Shift", "Sampler"}, [&ctx] { return ctx.glitchTab; }, [&ctx](int i) { ctx.glitchTab = i; });
}

std::unique_ptr<Page> glitchPage(Context& ctx, int tab) {
    if (tab == 2)
        return samplerPage(ctx);
    auto page = std::make_unique<Page>(ctx, "GLITCH", [&ctx, tab] {
        if (tab == 1)
            return flagOf(ctx, ParamId::shiftOn) ? name(ctx, ParamId::shiftMode) : std::string("Shift off");
        const bool c = flagOf(ctx, ParamId::crusher), m = flagOf(ctx, ParamId::comb);
        return std::string(c && m ? "Crusher + Comb" : c ? "Crusher" : m ? "Comb" : "Off");
    });
    Page& p = *page;
    glitchTabs(p, ctx);
    if (tab == 1) {
        p.setRole(
            "Ring modulation or a frequency shift on the cuts, struck by each cut and moved by a roll's repeats.");
        p.toggle(ParamId::shiftOn, "On");
        p.tokens(ParamId::shiftMode, nullptr, 11.0f, 12.0f);
        p.leftValue(ParamId::shiftChance, "CHANCE A BLOCK", 160.0f);
        const Axis hz{50.0f, 5000.0f, true}, lvl{0.0f, 1.2f};
        auto& g = p.display();
        g.setInsets(28.0f, 22.0f, 10.0f, 18.0f);
        g.watch = [&ctx] {
            return ctx.model.get(ParamId::shiftHz) * 0.01f + ctx.model.get(ParamId::shiftMode) * 7.0f +
                   ctx.model.get(ParamId::shiftOn) * 3.0f;
        };
        g.onPaint = [&ctx, hz, lvl](visage::Canvas& canvas, Graph& graph) {
            hba::kit::drawCaption(canvas, graph, "A 440 HZ TONE IN, WHAT COMES OUT");
            hba::kit::drawGrid(canvas, graph, hz, hba::kit::frequencyLines(hz.min, hz.max), lvl, {{0.0f, ""}});
            const auto played = ctx.model.playedParams();
            const double f = played[ParamId::shiftHz];
            const bool ring = choiceOf(ctx, ParamId::shiftMode) == 0;
            const auto bar = [&](double at, float height, unsigned colour) {
                const double a = std::abs(at);
                if (a < hz.min || a > hz.max)
                    return;
                const float x = graph.toX(hz.unit(static_cast<float>(a)));
                canvas.setColor(colour);
                canvas.rectangle(x - graph.px(1.0f), graph.toY(lvl.unit(height)), graph.px(2.0f),
                                 graph.toY(0.0f) - graph.toY(lvl.unit(height)));
            };
            bar(440.0, 1.0f, ctx.theme.inkA(0.35f));
            if (ring) {
                bar(440.0 + f, 0.5f, ctx.theme.accent);
                bar(440.0 - f, 0.5f, ctx.theme.accent);
            } else {
                bar(440.0 + f, 1.0f, ctx.theme.accent);
            }
        };
        p.valueAt(ParamId::shiftHz, "SHIFT", 0, 0);
        p.valueAt(ParamId::shiftEnv, "ENVELOPE", 1, 0);
        p.valueAt(ParamId::shiftRepeat, "REPEAT", 0, 1);
        p.valueAt(ParamId::shiftMix, "MIX", 1, 1);
        return page;
    }
    p.setRole("A crusher and a comb, each swept across a block between two settings drawn inside these bounds.");
    p.toggle(ParamId::crusher, "Crusher");
    p.toggle(ParamId::comb, "Comb");
    auto& type = p.tokens(ParamId::combType, "COMB", 11.0f, 12.0f);
    type.setRelevant([&ctx] { return flagOf(ctx, ParamId::comb); });

    constexpr float kHalf = (kCentreW - 16.0f) * 0.5f;
    auto& crush = p.display(kCentreX, kPlotTop, kHalf, kPlotH);
    crush.setInsets(10.0f, 22.0f, 10.0f, 14.0f);
    crush.watch = [&ctx] {
        return ctx.model.get(ParamId::bitsMin) + 3.1f * ctx.model.get(ParamId::bitsMax) +
               1.0e-3f * (ctx.model.get(ParamId::rateMin) + 2.0f * ctx.model.get(ParamId::rateMax)) +
               ctx.model.get(ParamId::crusher) * 11.0f;
    };
    crush.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        hba::kit::drawCaption(canvas, graph, "A 200 HZ CYCLE, CRUSHED");
        const auto played = ctx.model.playedParams();
        const double sr = sampleRateOf(ctx);
        const bool on = flagOf(ctx, ParamId::crusher);
        constexpr int n = 240;
        const double cycle = sr / 200.0; // samples
        for (int k = 0; k < 2; ++k) {
            const double bits = played[k == 0 ? ParamId::bitsMin : ParamId::bitsMax];
            const double rate = played[k == 0 ? ParamId::rateMin : ParamId::rateMax];
            const double step = bits < 24.0 ? std::pow(0.5, bits - 1.0) : 0.0;
            const double hold = std::max(sr / rate, 1.0);
            std::array<float, n> ys{};
            double phase = 0.0, held = 0.0;
            int done = 0;
            for (int s = 0; s < static_cast<int>(std::ceil(cycle)) && done < n; ++s) {
                const double x = 0.8 * std::sin(2.0 * std::numbers::pi * s / cycle);
                if (phase <= 0.0) {
                    held = on && step > 0.0 ? std::round(x / step) * step : x;
                    phase += on ? hold : 1.0;
                }
                phase -= 1.0;
                const int to = static_cast<int>(std::floor(static_cast<double>(s + 1) / cycle * n));
                for (; done < std::min(to, n); ++done)
                    ys[static_cast<std::size_t>(done)] = static_cast<float>(held);
            }
            Trace tr;
            tr.set(ys, -1.0f, 1.0f);
            tr.draw(canvas, graph, k == 0 ? Look::light : Look::ink, -1.0f, on ? 1.0f : 0.35f);
        }
    };
    auto& comb = p.display(kCentreX + kHalf + 16.0f, kPlotTop, kHalf, kPlotH);
    comb.setInsets(10.0f, 22.0f, 10.0f, 14.0f);
    const Axis hz{50.0f, 18000.0f, true}, db{-30.0f, 9.0f};
    comb.watch = [&ctx] {
        return ctx.model.get(ParamId::delayMin) + 3.1f * ctx.model.get(ParamId::delayMax) +
               ctx.model.get(ParamId::combFeedback) * 7.0f + ctx.model.get(ParamId::combType) * 5.0f +
               ctx.model.get(ParamId::comb) * 11.0f;
    };
    comb.onPaint = [&ctx, hz, db](visage::Canvas& canvas, Graph& graph) {
        hba::kit::drawCaption(canvas, graph, "THE COMB AT BOTH BOUNDS");
        hba::kit::drawGrid(canvas, graph, hz, hba::kit::frequencyLines(hz.min, hz.max), db,
                           dbLines(-24.0f, 6.0f, 12.0f));
        const auto played = ctx.model.playedParams();
        const double sr = sampleRateOf(ctx);
        const bool feedback = choiceOf(ctx, ParamId::combType) == 1;
        const double g = played[ParamId::combFeedback];
        const bool on = flagOf(ctx, ParamId::comb);
        for (int k = 0; k < 2; ++k) {
            const double ms = played[k == 0 ? ParamId::delayMin : ParamId::delayMax];
            const double d = ms * 0.001 * sr;
            // Each pixel column holds many teeth at a long delay: drawn as the range the response spans in it (its
            // lowest and highest), so the comb reads as a comb rather than an alias.
            const int columns = std::max(1, static_cast<int>(graph.plotW()));
            constexpr int kPerColumn = 24;
            canvas.setColor(k == 0 ? ctx.theme.accentA(on ? 0.75f : 0.25f) : ctx.theme.inkA(on ? 0.45f : 0.18f));
            for (int c = 0; c < columns; ++c) {
                float lo = 1.0e9f, hi = -1.0e9f;
                for (int j = 0; j < kPerColumn; ++j) {
                    const double f = hz.value((static_cast<float>(c) + static_cast<float>(j) / kPerColumn) /
                                              static_cast<float>(columns));
                    const double w = 2.0 * std::numbers::pi * f / sr;
                    const Cplx z = std::polar(1.0, -w * d);
                    // Feedforward: half the input and half the delayed; feedback: (0.99 - g) in, g of the delayed
                    // back (small-signal: its soft clip is the identity under 0.8).
                    const Cplx h = feedback ? (0.99 - g) / (1.0 - g * z) : 0.5 * (1.0 + z);
                    const float v = std::clamp(toDb(std::abs(h)), db.min, db.max);
                    lo = std::min(lo, v);
                    hi = std::max(hi, v);
                }
                const float y0 = graph.toY(db.unit(hi)), y1 = graph.toY(db.unit(lo));
                canvas.rectangle(graph.plotX() + static_cast<float>(c), y0, 1.0f, std::max(1.0f, y1 - y0));
            }
        }
    };
    p.valueAt(ParamId::bitsMin, "BITS LOW", 0, 0);
    p.valueAt(ParamId::bitsMax, "BITS HIGH", 1, 0);
    p.valueAt(ParamId::rateMin, "RATE LOW", 0, 1);
    p.valueAt(ParamId::rateMax, "RATE HIGH", 1, 1);
    p.valueAt(ParamId::delayMin, "DELAY LOW", 0, 2);
    p.valueAt(ParamId::delayMax, "DELAY HIGH", 1, 2);
    p.valueAt(ParamId::combFeedback, "FEEDBACK", 0, 3);
    return page;
}

namespace {

// The impact filter's response at rest, as the engine plays it (livecut::engine::restingFilterGain: its TPT filters
// at the bilinear ratio at the engine's rate, Suction's and Sweep's level hold, the mix), for the values as played.
double filterGain(const Params& played, double hz, double sr) {
    return livecut::engine::restingFilterGain(livecut::engine::settingsFrom(played).impact.filter, hz, sr);
}

// The cut envelope as the engine runs it: a straight rise over Strike, then a fall to -60 dB over Decay.
double envelopeAt(double ms, double strikeMs, double decayMs) {
    if (ms < strikeMs)
        return strikeMs > 0.0 ? ms / strikeMs : 1.0;
    return std::pow(10.0, -3.0 * (ms - strikeMs) / std::max(decayMs, 1.0e-3));
}

void impactTabs(Page& p, Context& ctx) {
    p.setTabs({"Filter", "Drive", "Transient"}, [&ctx] { return ctx.impactTab; }, [&ctx](int i) { ctx.impactTab = i; });
}

} // namespace

std::unique_ptr<Page> impactPage(Context& ctx, int tab) {
    auto page = std::make_unique<Page>(ctx, "IMPACT", [&ctx, tab] {
        if (tab == 0)
            return flagOf(ctx, ParamId::filterOn) ? name(ctx, ParamId::filterType) : std::string("Filter off");
        if (tab == 1)
            return flagOf(ctx, ParamId::driveOn) ? name(ctx, ParamId::driveMode) : std::string("Drive off");
        return flagOf(ctx, ParamId::transientOn) ? std::string("Transient") : std::string("Transient off");
    });
    Page& p = *page;
    impactTabs(p, ctx);
    if (tab == 0) {
        p.setRole("A filter every cut strikes: its envelope opens it, a roll moves it. Suction squeezes; Sweep rings.");
        p.toggle(ParamId::filterOn, "On");
        p.tokens(ParamId::filterType, nullptr, 11.0f, 10.0f);
        p.leftValue(ParamId::filterChance, "CHANCE A BLOCK", 160.0f);
        const Axis hz{30.0f, 20000.0f, true}, db{-36.0f, 18.0f};
        auto& g = p.display();
        g.setInsets(28.0f, 22.0f, 10.0f, 18.0f);
        g.watch = [&ctx] {
            Key k;
            for (const auto id : {ParamId::filterType, ParamId::filterCutoff, ParamId::filterQ, ParamId::squeeze,
                                  ParamId::filterOn, ParamId::filterMix})
                k(static_cast<double>(ctx.model.get(id)));
            return k.asFloat();
        };
        g.onPaint = [&ctx, hz, db](visage::Canvas& canvas, Graph& graph) {
            hba::kit::drawCaption(canvas, graph, "AT REST  \xc2\xb7  EACH CUT'S ENVELOPE OPENS IT");
            hba::kit::drawGrid(canvas, graph, hz, hba::kit::frequencyLines(hz.min, hz.max), db,
                               dbLines(-36.0f, 12.0f, 12.0f));
            const auto played = ctx.model.playedParams();
            const double sr = sampleRateOf(ctx);
            std::array<float, 360> ys{};
            for (std::size_t i = 0; i < ys.size(); ++i)
                ys[i] =
                    toDb(filterGain(played, hz.value(static_cast<float>(i) / static_cast<float>(ys.size() - 1)), sr));
            Trace tr;
            tr.set(ys, db.min, db.max);
            tr.draw(canvas, graph, Look::light, 0.0f, flagOf(ctx, ParamId::filterOn) ? 1.0f : 0.4f);
        };
        // On the curve at the cutoff: across moves the cutoff; up and down the resonance, found so the curve passes
        // through the pointer there (the response at the cutoff rises with it for every type).
        auto h = hba::kit::handle(ctx.model, "Cutoff", ParamId::filterCutoff, ParamId::filterQ);
        h.place = [&ctx, hz, db](bool played) {
            auto at = ctx.model.setValues();
            if (played) {
                at[ParamId::filterCutoff] = ctx.model.played(static_cast<int>(ParamId::filterCutoff));
                at[ParamId::filterQ] = ctx.model.played(static_cast<int>(ParamId::filterQ));
            }
            const float c = at[ParamId::filterCutoff];
            return visage::Point{hz.unit(c), db.unit(toDb(filterGain(at, c, sampleRateOf(ctx))))};
        };
        h.pick = [&ctx, hz, db](visage::Point u) {
            const float c = std::clamp(hz.value(u.x), 30.0f, 18000.0f);
            ctx.model.set(ParamId::filterCutoff, c);
            auto at = ctx.model.setValues();
            at[ParamId::filterCutoff] = c;
            const double target = db.value(u.y), sr = sampleRateOf(ctx);
            const auto gainAt = [&](double q) {
                at[ParamId::filterQ] = static_cast<float>(q);
                return static_cast<double>(toDb(filterGain(at, c, sr)));
            };
            double lo = std::log(0.5), hi = std::log(8.0);
            if (std::abs(gainAt(8.0) - gainAt(0.5)) < 0.05)
                return; // a resonance that changes nothing here (a wide Suction band): leave it
            const bool rising = gainAt(8.0) > gainAt(0.5);
            for (int i = 0; i < 40; ++i) {
                const double mid = 0.5 * (lo + hi);
                if ((gainAt(std::exp(mid)) < target) == rising)
                    lo = mid;
                else
                    hi = mid;
            }
            ctx.model.set(ParamId::filterQ, static_cast<float>(std::exp(0.5 * (lo + hi))));
        };
        g.addHandle(std::move(h));
        p.valueAt(ParamId::filterCutoff, "CUTOFF", 0, 0);
        p.valueAt(ParamId::filterQ, "RESONANCE", 1, 0);
        p.valueAt(ParamId::filterEnv, "ENVELOPE", 0, 1);
        p.valueAt(ParamId::filterRepeat, "REPEAT", 1, 1);
        const auto is = [&ctx](FilterType t) {
            return [&ctx, t] { return choiceOf(ctx, ParamId::filterType) == static_cast<int>(t); };
        };
        p.valueAt(ParamId::squeeze, "SQUEEZE", 0, 2).setRelevant(is(FilterType::suction));
        p.valueAt(ParamId::tailLevel, "TAIL", 1, 2).setRelevant(is(FilterType::sweep));
        p.valueAt(ParamId::tailDecay, "TAIL DECAY", 0, 3).setRelevant(is(FilterType::sweep));
        p.valueAt(ParamId::filterMix, "MIX", 1, 3);
    } else if (tab == 1) {
        p.setRole("A drive every cut strikes, harder at its envelope's peak. Drawn at rest; ADAA tames its aliasing.");
        p.toggle(ParamId::driveOn, "On");
        p.tokens(ParamId::driveMode, nullptr, 11.0f, 10.0f);
        p.leftValue(ParamId::driveChance, "CHANCE A BLOCK", 160.0f);
        const Axis in{-1.0f, 1.0f}, out{-1.2f, 1.2f};
        auto& g = p.display();
        g.setInsets(28.0f, 22.0f, 10.0f, 18.0f);
        g.watch = [&ctx] {
            return ctx.model.get(ParamId::driveDb) + 31.0f * ctx.model.get(ParamId::driveMode) +
                   7.0f * ctx.model.get(ParamId::driveMix) + ctx.model.get(ParamId::driveOn) * 101.0f;
        };
        g.onPaint = [&ctx, in, out](visage::Canvas& canvas, Graph& graph) {
            hba::kit::drawCaption(canvas, graph, "TRANSFER  \xc2\xb7  AT REST, MIX APPLIED");
            hba::kit::drawGrid(canvas, graph, in, {{-1.0f, "-1"}, {0.0f, "0", true}, {1.0f, "1"}}, out,
                               {{-1.0f, "-1"}, {0.0f, "0", true}, {1.0f, "1"}});
            const auto played = ctx.model.playedParams();
            const auto mode = static_cast<livecut::engine::ImpactParameters::Drive::Mode>(
                std::clamp(static_cast<int>(std::lround(played[ParamId::driveMode])), 0, 5));
            const double gainLin =
                std::pow(10.0, std::clamp(static_cast<double>(played[ParamId::driveDb]), 0.0, 30.0) / 20.0);
            const double mix = played[ParamId::driveMix];
            std::array<float, 240> ys{};
            for (std::size_t i = 0; i < ys.size(); ++i) {
                const double x = in.value(static_cast<float>(i) / static_cast<float>(ys.size() - 1));
                const double shaped = livecut::engine::driveTransfer(mode, x * gainLin);
                ys[i] = static_cast<float>(x + mix * (shaped - x));
            }
            Trace tr;
            tr.set(ys, out.min, out.max);
            tr.draw(canvas, graph, Look::light, -1.0f, flagOf(ctx, ParamId::driveOn) ? 1.0f : 0.4f);
        };
        // On the curve at half scale in: drag it up or down for more or less drive.
        auto drive = hba::kit::handleY(ctx.model, "Drive", ParamId::driveDb);
        drive.place = [&ctx, in, out](bool played) {
            const auto mode = static_cast<livecut::engine::ImpactParameters::Drive::Mode>(
                std::clamp(choiceOf(ctx, ParamId::driveMode), 0, 5));
            const double db =
                played ? ctx.model.played(static_cast<int>(ParamId::driveDb)) : ctx.model.get(ParamId::driveDb);
            const double mix =
                played ? ctx.model.played(static_cast<int>(ParamId::driveMix)) : ctx.model.get(ParamId::driveMix);
            const double shaped =
                livecut::engine::driveTransfer(mode, 0.5 * std::pow(10.0, std::clamp(db, 0.0, 30.0) / 20.0));
            return visage::Point{in.unit(0.5f), out.unit(static_cast<float>(0.5 + mix * (shaped - 0.5)))};
        };
        drive.follow = false;
        g.addHandle(std::move(drive));
        p.valueAt(ParamId::driveDb, "DRIVE", 0, 0);
        p.valueAt(ParamId::driveEnv, "ENVELOPE", 1, 0);
        p.valueAt(ParamId::driveRepeat, "REPEAT", 0, 1);
        p.valueAt(ParamId::driveMix, "MIX", 1, 1);
        p.valueAt(ParamId::impactAttack, "MOD ATTACK", 0, 2);
        p.valueAt(ParamId::impactDecay, "MOD DECAY", 1, 2);
    } else {
        p.setRole(
            "Every cut triggers a mod envelope driving Filter, Drive and Shift. Transient shapes each hit's punch.");
        p.toggle(ParamId::transientOn, "Transient shaper");
        p.leftValue(ParamId::transientChance, "CHANCE A BLOCK", 160.0f);
        const Axis ms{0.0f, 400.0f, false, true}, lvl{0.0f, 1.05f};
        auto& g = p.display();
        g.setInsets(28.0f, 22.0f, 10.0f, 18.0f);
        g.watch = [&ctx] { return ctx.model.get(ParamId::impactAttack) + 0.37f * ctx.model.get(ParamId::impactDecay); };
        g.onPaint = [&ctx, ms, lvl](visage::Canvas& canvas, Graph& graph) {
            hba::kit::drawCaption(canvas, graph, "MOD ENVELOPE  \xc2\xb7  DRIVES FILTER, DRIVE & SHIFT");
            hba::kit::drawGrid(canvas, graph, ms, {{10.0f, "10"}, {50.0f, "50"}, {100.0f, "100"}, {200.0f, "200 ms"}},
                               lvl, {{0.0f, ""}, {1.0f, ""}});
            const auto played = ctx.model.playedParams();
            std::array<float, 260> ys{};
            for (std::size_t i = 0; i < ys.size(); ++i)
                ys[i] =
                    static_cast<float>(envelopeAt(ms.value(static_cast<float>(i) / static_cast<float>(ys.size() - 1)),
                                                  played[ParamId::impactAttack], played[ParamId::impactDecay]));
            Trace tr;
            tr.set(ys, lvl.min, lvl.max);
            tr.draw(canvas, graph, Look::light, 0.0f);
        };
        auto strike = hba::kit::handleX(ctx.model, "Mod Attack", ParamId::impactAttack);
        strike.place = [&ctx, ms, lvl](bool played) {
            const float a = played ? ctx.model.played(static_cast<int>(ParamId::impactAttack))
                                   : ctx.model.get(ParamId::impactAttack);
            return visage::Point{ms.unit(a), lvl.unit(1.0f)};
        };
        strike.pick = [&ctx, ms](visage::Point u) {
            ctx.model.set(ParamId::impactAttack, std::clamp(ms.value(u.x), 0.0f, 25.0f));
        };
        g.addHandle(std::move(strike));
        auto decay = hba::kit::handleX(ctx.model, "Mod Decay", ParamId::impactDecay);
        decay.place = [&ctx, ms, lvl](bool played) {
            const float a = played ? ctx.model.played(static_cast<int>(ParamId::impactAttack))
                                   : ctx.model.get(ParamId::impactAttack);
            const float d =
                played ? ctx.model.played(static_cast<int>(ParamId::impactDecay)) : ctx.model.get(ParamId::impactDecay);
            return visage::Point{ms.unit(std::min(a + d / 3.0f, ms.max)), lvl.unit(0.1f)}; // where it is down 20 dB
        };
        decay.pick = [&ctx, ms](visage::Point u) {
            const float a = ctx.model.get(ParamId::impactAttack);
            ctx.model.set(ParamId::impactDecay, std::clamp(3.0f * (ms.value(u.x) - a), 5.0f, 1000.0f));
        };
        g.addHandle(std::move(decay));
        p.valueAt(ParamId::impactAttack, "MOD ATTACK", 0, 0);
        p.valueAt(ParamId::impactDecay, "MOD DECAY", 1, 0);
        p.valueAt(ParamId::transientAttack, "ATTACK", 0, 1);
        p.valueAt(ParamId::transientSustain, "SUSTAIN", 1, 1);
        p.valueAt(ParamId::transientTime, "TIME", 0, 2);
        p.valueAt(ParamId::transientMix, "MIX", 1, 2);
    }
    return page;
}

std::unique_ptr<Page> samplerPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "GLITCH", [] { return std::string("Sampler"); });
    Page& p = *page;
    glitchTabs(p, ctx);
    p.setRole("Add 12-bit sampler colour or grain tails after the cuts. Both mixes start dry.");
    p.leftValue(ParamId::samplerMix, "SAMPLER MIX", 200.f);
    p.leftValue(ParamId::samplerClock, "CLOCK", 200.f);
    p.toggle(ParamId::glitchBypass, "Bypass Glitch");
    p.valueAt(ParamId::grainMix, "GRAIN MIX", 0, 3);
    const Axis ms{-15.0f, 265.0f}, st{-14.0f, 14.0f};
    auto& g = p.display();
    g.setInsets(28.0f, 22.0f, 10.0f, 18.0f);
    g.watch = [&ctx] {
        Key k;
        for (const auto id : {ParamId::grainSize, ParamId::grainDensity, ParamId::grainSpread, ParamId::grainPitch})
            k(static_cast<double>(ctx.model.get(id)));
        return k.asFloat();
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, ms, st](visage::Canvas& canvas, Graph& graph) {
        using Grain = livecut::engine::FractureParameters::Grain;
        const auto played = ctx.model.playedParams();
        const float spread = played[ParamId::grainSpread];
        const float pitch = played[ParamId::grainPitch] / 100.0f;
        const float hop = played[ParamId::grainSize] / played[ParamId::grainDensity];
        char caption[72];
        std::snprintf(caption, sizeof caption, "TAIL GRAINS  ·  %.1f MS APART", static_cast<double>(hop));
        hba::kit::drawCaption(canvas, graph, caption);
        hba::kit::drawGrid(canvas, graph, ms, {{0.0f, "now", true}, {100.0f, "100"}, {200.0f, "200 ms back"}}, st,
                           {{-12.0f, "-12"}, {0.0f, "0 st", true}, {12.0f, "+12"}});
        const float x0 = graph.toX(ms.unit(0.0f));
        const float r = graph.px(3.5f);
        for (const auto step : Grain::steps) {
            const float x = graph.toX(ms.unit(Grain::reach(step) * spread));
            const float y = graph.toY(st.unit(step * pitch));
            canvas.setColor(ctx.theme.accentA(0.45f));
            canvas.rectangle(x0, y - graph.px(1.0f), std::max(1.0f, x - x0), graph.px(2.0f));
            canvas.setColor(ctx.theme.accentA(0.85f));
            canvas.circle(x - r, y - r, 2.0f * r);
        }
    };
    auto cloud = hba::kit::handle(ctx.model, "Spread & Pitch", ParamId::grainSpread, ParamId::grainPitch);
    cloud.place = [&ctx, ms, st](bool played) {
        const float sp =
            played ? ctx.model.played(static_cast<int>(ParamId::grainSpread)) : ctx.model.get(ParamId::grainSpread);
        const float pt =
            (played ? ctx.model.played(static_cast<int>(ParamId::grainPitch)) : ctx.model.get(ParamId::grainPitch)) /
            100.0f;
        return visage::Point{ms.unit(std::clamp(sp, 0.0f, 250.0f)), st.unit(std::clamp(pt, 0.0f, 12.0f))};
    };
    cloud.pick = [&ctx, ms, st](visage::Point u) {
        ctx.model.set(ParamId::grainSpread, std::clamp(ms.value(u.x), 0.0f, 250.0f));
        ctx.model.set(ParamId::grainPitch, std::clamp(st.value(u.y) * 100.0f, 0.0f, 1200.0f));
    };
    g.addHandle(std::move(cloud));
    p.valueAt(ParamId::grainActivity, "ACTIVITY", 0, 0);
    p.valueAt(ParamId::grainSize, "SIZE", 1, 0);
    p.valueAt(ParamId::grainDensity, "DENSITY", 0, 1);
    p.valueAt(ParamId::grainSpread, "SPREAD", 1, 1);
    p.valueAt(ParamId::grainPitch, "PITCH SPREAD", 0, 2);
    p.valueAt(ParamId::grainPan, "PAN SPREAD", 1, 2);
    return page;
}

std::unique_ptr<Page> tapeCutPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "CUT", [] { return std::string("Tape"); });
    Page& p = *page;
    p.setTabs({"Mode", "Phrase"}, [&ctx] { return ctx.cutTab; }, [&ctx](int i) { ctx.cutTab = i; });
    p.setRole("Varispeeds each cut. Stops let the track play, brake it onto the grid and spin it back up.");
    p.tokens(ParamId::tapeLayout, "TAPE", 11.0f, 12.0f);
    p.toggle(ParamId::tapeAlternate, "Alternate speeds");
    const Axis t{0.0f, 1.0f}, v{0.0f, 1.25f};
    auto& g = p.display();
    g.setInsets(28.0f, 22.0f, 10.0f, 18.0f);
    g.watch = [&ctx] {
        Key k;
        for (const auto id :
             {ParamId::tapeStart, ParamId::tapeEnd, ParamId::tapeCurve, ParamId::tapeLayout, ParamId::tapeStop})
            k(static_cast<double>(ctx.model.get(id)));
        return k.asFloat();
    };
    g.onPaint = [&ctx, t, v](visage::Canvas& canvas, Graph& graph) {
        const bool stops = choiceOf(ctx, ParamId::tapeLayout) == static_cast<int>(TapeLayout::stops);
        hba::kit::drawCaption(canvas, graph, stops ? "A STOP'S SPEED, THEN ITS SPIN-UP" : "SPEED ACROSS A CYCLE");
        hba::kit::drawGrid(canvas, graph, t, {{0.0f, ""}, {0.5f, ""}, {1.0f, ""}}, v,
                           {{0.0f, "0"}, {0.5f, "0.5"}, {1.0f, "1\xc3\x97", true}});
        const auto played = ctx.model.playedParams();
        using Tape = livecut::engine::FractureParameters::Tape;
        constexpr int frames = 1000;
        livecut::engine::TapeTrajectory tr;
        std::array<float, 240> ys{};
        if (stops) {
            const double brake = kBeatChoices[static_cast<std::size_t>(choiceOf(ctx, ParamId::tapeStop))];
            const double total = brake + livecut::engine::tapeSpinUpBeats;
            const int brakeFrames = std::max(1, static_cast<int>(std::lround(frames * brake / total)));
            const int upFrames = std::max(1, frames - brakeFrames);
            livecut::engine::TapeTrajectory up;
            tr.start(1.0, 0.0, brakeFrames, Tape::Curve::quadratic);
            up.start(0.0, 1.0, upFrames, Tape::Curve::catchUp);
            for (std::size_t i = 0; i < ys.size(); ++i) {
                const int f =
                    static_cast<int>(static_cast<double>(i) / static_cast<double>(ys.size() - 1) * (frames - 1));
                ys[i] = static_cast<float>(f < brakeFrames ? tr.speed(f)
                                                           : up.speed(std::min(f - brakeFrames, upFrames - 1)));
            }
        } else {
            const auto curve = choiceOf(ctx, ParamId::tapeCurve) == 0 ? Tape::Curve::linear : Tape::Curve::smooth;
            tr.start(played[ParamId::tapeStart], played[ParamId::tapeEnd], frames, curve);
            for (std::size_t i = 0; i < ys.size(); ++i)
                ys[i] = static_cast<float>(tr.speed(
                    static_cast<int>(static_cast<double>(i) / static_cast<double>(ys.size() - 1) * (frames - 1))));
        }
        Trace trace;
        trace.set(ys, v.min, v.max);
        trace.draw(canvas, graph, Look::light, 0.0f, 1.0f);
    };
    const auto layout = [&ctx](TapeLayout l) {
        return [&ctx, l] { return choiceOf(ctx, ParamId::tapeLayout) == static_cast<int>(l); };
    };
    p.valueAt(ParamId::tapeStart, "START SPEED", 0, 0).setRelevant(layout(TapeLayout::cycle));
    p.valueAt(ParamId::tapeEnd, "END SPEED", 1, 0).setRelevant(layout(TapeLayout::cycle));
    p.valueAt(ParamId::tapeDensity, "STOPS", 0, 1).setRelevant(layout(TapeLayout::stops));
    auto& curve = p.own<hba::kit::Chooser>(ctx, static_cast<int>(ParamId::tapeCurve), "CURVE");
    auto& cycle = p.own<hba::kit::Chooser>(ctx, static_cast<int>(ParamId::tapeCycle), "CYCLE");
    auto& stop = p.own<hba::kit::Chooser>(ctx, static_cast<int>(ParamId::tapeStop), "STOP");
    curve.setRelevant(layout(TapeLayout::cycle));
    cycle.setRelevant(layout(TapeLayout::cycle));
    stop.setRelevant(layout(TapeLayout::stops));
    constexpr float kColumn2 = kRightX + hba::kit::kValueW + hba::kit::kValueGap;
    constexpr float kRow2 = hba::kit::kValueTop + 2.0f * hba::kit::kValuePitch + 6.0f;
    p.place(curve, kRightX, kRow2, hba::kit::kValueW, 22.0f);
    p.place(cycle, kColumn2, kRow2, hba::kit::kValueW, 22.0f);
    p.place(stop, kColumn2, hba::kit::kValueTop + hba::kit::kValuePitch + 6.0f, hba::kit::kValueW, 22.0f);
    return page;
}

std::unique_ptr<Page> resonancePage(Context& ctx, int tab) {
    auto page = std::make_unique<Page>(ctx, "RESONANCE", [&ctx, tab] {
        if (tab < 2)
            return flagOf(ctx, ParamId::resonatorOn) ? valueText(ctx, ParamId::resonatorRoot)
                                                     : std::string("Resonator off");
        return flagOf(ctx, ParamId::spectral) ? std::string("Spectral") : std::string("Spectral off");
    });
    Page& p = *page;
    p.setTabs(
        {"Resonator", "Voices", "Spectral"}, [&ctx] { return ctx.resonanceTab; },
        [&ctx](int i) { ctx.resonanceTab = i; });
    if (tab == 0 || tab == 1) {
        if (tab == 0) {
            p.setRole(
                "Four tuned voices the cuts strike: a chord over a root, ringing for Decay. Drag the root along.");
            p.toggle(ParamId::resonatorOn, "On");
            p.tokens(ParamId::effectOrder, "ORDER", 10.0f, 10.0f);
        } else {
            p.setRole("The chord: each voice an interval over the root and a level. Drag a voice along for its "
                      "interval, up for its level.");
            p.toggle(ParamId::resonatorOn, "On");
        }
        const Axis hz{30.0f, 4000.0f, true}, lvl{0.0f, 1.15f};
        auto& g = p.display();
        g.setInsets(28.0f, 22.0f, 10.0f, 18.0f);
        g.watch = [&ctx] {
            Key k;
            for (int v = 0; v < kResonatorVoices; ++v)
                k(static_cast<double>(ctx.model.get(intervalParam(v))))(
                    static_cast<double>(ctx.model.get(weightParam(v))));
            k(static_cast<double>(ctx.model.get(ParamId::resonatorRoot)))(
                static_cast<double>(ctx.model.get(ParamId::resonatorOn)));
            return k.asFloat();
        };
        g.onPaint = [&ctx, hz, lvl](visage::Canvas& canvas, Graph& graph) {
            hba::kit::drawCaption(canvas, graph, "THE VOICES, AT THEIR PITCHES AND LEVELS");
            hba::kit::drawGrid(canvas, graph, hz, hba::kit::frequencyLines(hz.min, hz.max), lvl, {{0.0f, ""}});
            const auto played = ctx.model.playedParams();
            const double root = played[ParamId::resonatorRoot];
            const bool on = flagOf(ctx, ParamId::resonatorOn);
            float lastLabel = -1.0e9f; // a note name only where it has room
            for (int v = 0; v < kResonatorVoices; ++v) {
                const double f = root * std::exp2(std::round(played[intervalParam(v)]) / 12.0);
                const float x = graph.toX(hz.unit(static_cast<float>(f)));
                const float top = graph.toY(lvl.unit(played[weightParam(v)]));
                canvas.setColor(ctx.theme.accentA(on ? 0.85f : 0.3f));
                canvas.rectangle(x - graph.px(1.0f), top, graph.px(2.0f), graph.toY(0.0f) - top);
                if (std::abs(x - lastLabel) >= graph.px(30.0f)) {
                    text(canvas, ctx, hba::kit::noteName(static_cast<float>(f)), x - graph.px(20.0f),
                         top - graph.px(16.0f), graph.px(40.0f), graph.px(14.0f), 9.5f, 0.6f, Weight::regular,
                         visage::Font::kCenter);
                    lastLabel = x;
                }
            }
        };
        if (tab == 0) {
            auto root = hba::kit::handleX(ctx.model, "Root", ParamId::resonatorRoot);
            root.xUnit = [hz](float value) { return hz.unit(value); };
            root.xValue = [hz](float u) { return hz.value(u); };
            root.fixedY = 0.04f;
            g.addHandle(std::move(root));
            p.valueAt(ParamId::resonatorRoot, "ROOT", 0, 0);
            p.valueAt(ParamId::resonatorDecay, "DECAY", 1, 0);
            p.valueAt(ParamId::resonatorExcite, "EXCITE", 0, 1);
            p.valueAt(ParamId::resonatorMix, "MIX", 1, 1);
        } else {
            // Each voice is a handle at its pitch and level: across, its interval in whole semitones over the root;
            // up, its level.
            for (int v = 0; v < kResonatorVoices; ++v) {
                auto h =
                    hba::kit::handle(ctx.model, "Voice " + std::to_string(v + 1), intervalParam(v), weightParam(v));
                h.place = [&ctx, hz, lvl, v](bool played) {
                    const auto at = played ? ctx.model.playedParams() : ctx.model.setValues();
                    const double f = at[ParamId::resonatorRoot] * std::exp2(std::round(at[intervalParam(v)]) / 12.0);
                    return visage::Point{hz.unit(static_cast<float>(f)), lvl.unit(at[weightParam(v)])};
                };
                h.pick = [&ctx, hz, lvl, v](visage::Point u) {
                    const double root = ctx.model.get(ParamId::resonatorRoot);
                    const double st = std::round(12.0 * std::log2(hz.value(u.x) / root));
                    ctx.model.set(intervalParam(v), static_cast<float>(std::clamp(st, -12.0, 24.0)));
                    ctx.model.set(weightParam(v), std::clamp(lvl.value(u.y), 0.0f, 1.0f));
                };
                g.addHandle(std::move(h));
                p.valueAt(intervalParam(v), ("VOICE " + std::to_string(v + 1)).c_str(), 0, v);
                p.valueAt(weightParam(v), ("LEVEL " + std::to_string(v + 1)).c_str(), 1, v);
            }
        }
    } else {
        p.setRole("Freeze holds the spectrum, Smear blurs it over time. The FFT adds latency, reported to the host.");
        p.toggle(ParamId::spectral, "Spectral engine");
        p.toggle(ParamId::freeze, "Freeze");
        const Axis ms{0.0f, 2000.0f}, lvl{0.0f, 1.05f};
        auto& g = p.display();
        g.setInsets(28.0f, 22.0f, 10.0f, 18.0f);
        g.watch = [&ctx] { return ctx.model.get(ParamId::smear) + 3.0f * ctx.model.get(ParamId::freeze); };
        g.onPaint = [&ctx, ms, lvl](visage::Canvas& canvas, Graph& graph) {
            hba::kit::drawCaption(canvas, graph, "HOW LONG A MOMENT LINGERS");
            hba::kit::drawGrid(canvas, graph, ms, {{500.0f, "0.5"}, {1000.0f, "1"}, {1500.0f, "1.5"}, {2000.0f, "2 s"}},
                               lvl, {{0.0f, ""}});
            const auto played = ctx.model.playedParams();
            const bool freeze = flagOf(ctx, ParamId::freeze);
            const double smear = played[ParamId::smear];
            std::array<float, 200> ys{};
            for (std::size_t i = 0; i < ys.size(); ++i) {
                const double t = ms.value(static_cast<float>(i) / static_cast<float>(ys.size() - 1));
                ys[i] = freeze ? 1.0f : static_cast<float>(smear > 0.0 ? std::exp(-t / smear) : (t <= 0.0 ? 1.0 : 0.0));
            }
            Trace tr;
            tr.set(ys, lvl.min, lvl.max);
            tr.draw(canvas, graph, Look::light, 0.0f, flagOf(ctx, ParamId::spectral) ? 1.0f : 0.4f);
        };
        p.valueAt(ParamId::smear, "SMEAR", 0, 0);
        p.valueAt(ParamId::spectralMix, "MIX", 1, 0);
    }
    return page;
}

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT", [&ctx] { return valueText(ctx, ParamId::mix) + " wet"; });
    Page& p = *page;
    p.setRole("The mix, the level, the safety limiter, the sub kept steady, and Studio's look-ahead.");
    p.toggle(ParamId::limiter, "Limiter");
    p.tokens(ParamId::mode, "MODE", 11.0f, 12.0f);
    p.toggle(ParamId::attackAlign, "Attack align (Studio)");

    // The level through the output stage: Output's gain, then the limiter (the identity to -1.1 dBFS, a smooth
    // shoulder under -0.13 dBFS), and where the last block's peaks sat, in and out.
    const Axis in{-36.0f, 6.0f}, out{-36.0f, 6.0f};
    auto& g = p.display(kCentreX, kPlotTop, 300.0f, kPlotH);
    g.setInsets(26.0f, 22.0f, 10.0f, 18.0f);
    g.watch = [&ctx] { return ctx.model.get(ParamId::limiter) * 3.0f + ctx.model.get(ParamId::output) * 0.1f; };
    g.animate = [&ctx] { return ctx.model.visuals().playing; };
    g.onPaint = [&ctx, in, out](visage::Canvas& canvas, Graph& graph) {
        const bool limit = flagOf(ctx, ParamId::limiter);
        hba::kit::drawCaption(canvas, graph, limit ? "LEVEL IN AND OUT  \xc2\xb7  LIMITED" : "LEVEL IN AND OUT");
        hba::kit::drawGrid(canvas, graph, in, {{-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0 dB", true}}, out,
                           {{-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0", true}});
        const double gain = std::pow(10.0, ctx.model.playedParams()[ParamId::output] / 20.0);
        std::array<float, 200> c{};
        for (std::size_t i = 0; i < c.size(); ++i) {
            const double x =
                std::pow(10.0, in.value(static_cast<float>(i) / static_cast<float>(c.size() - 1)) / 20.0) * gain;
            const double y =
                limit ? hba::dsp::softClip(x, livecut::engine::kLimiterKnee, livecut::engine::kLimiterCeiling) : x;
            c[i] = toDb(y);
        }
        Trace tr;
        tr.set(c, out.min, out.max);
        tr.draw(canvas, graph, Look::light, 0.0f);
        const auto& v = ctx.model.visuals();
        const float inPeak = std::max(v.inPeakL, v.inPeakR), outPeak = std::max(v.outPeakL, v.outPeakR);
        if (v.playing && inPeak > 1.0e-5f) {
            canvas.setColor(ctx.theme.inkA(0.35f));
            canvas.rectangle(graph.toX(in.unit(toDb(inPeak))), graph.plotY(), 1.0f, graph.plotH());
        }
        if (v.playing && outPeak > 1.0e-5f) {
            canvas.setColor(ctx.theme.accentA(0.6f));
            canvas.rectangle(graph.plotX(), graph.toY(out.unit(toDb(outPeak))), graph.plotW(), 1.0f);
        }
    };
    auto level = hba::kit::handleY(ctx.model, "Output", ParamId::output);
    // On the curve at -12 dB in: up and down is the output level, through the limiter's shoulder when it is on.
    const auto through = [&ctx](double db) {
        const double x = std::pow(10.0, db / 20.0);
        return static_cast<double>(
            toDb(flagOf(ctx, ParamId::limiter)
                     ? hba::dsp::softClip(x, livecut::engine::kLimiterKnee, livecut::engine::kLimiterCeiling)
                     : x));
    };
    level.place = [&ctx, in, out, through](bool played) {
        const float o = played ? ctx.model.played(static_cast<int>(ParamId::output)) : ctx.model.get(ParamId::output);
        return visage::Point{in.unit(-12.0f), out.unit(static_cast<float>(through(-12.0 + o)))};
    };
    level.pick = [&ctx, out, through](visage::Point u) {
        const double target = out.value(u.y);
        double lo = -24.0, hi = 24.0; // the output level whose -12 dB comes out at the pointer
        for (int i = 0; i < 40; ++i) {
            const double mid = 0.5 * (lo + hi);
            (through(-12.0 + mid) < target ? lo : hi) = mid;
        }
        ctx.model.set(ParamId::output, static_cast<float>(0.5 * (lo + hi)));
    };
    g.addHandle(std::move(level));

    // The meters: in and out, sample peaks over the last block, and the limiter's reduction.
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const auto& v = ctx.model.visuals();
        const float x = p.px(kCentreX + 318.0f), top = p.px(kPlotTop + 22.0f), h = p.px(kPlotH - 40.0f);
        const auto meter = [&](float at, float peak, const char* label, unsigned colour) {
            const float db = std::clamp(toDb(peak), -48.0f, 0.0f);
            const float frac = (db + 48.0f) / 48.0f;
            canvas.setColor(ctx.theme.inkA(0.08f));
            canvas.rectangle(at, top, p.px(8.0f), h);
            canvas.setColor(colour);
            canvas.rectangle(at, top + h * (1.0f - frac), p.px(8.0f), h * frac);
            caps(canvas, ctx, label, at - p.px(6.0f), top + h + p.px(4.0f), p.px(12.0f), 0.45f, 8.0f);
        };
        meter(x, std::max(v.inPeakL, v.inPeakR), "IN", ctx.theme.inkA(0.7f));
        meter(x + p.px(30.0f), std::max(v.outPeakL, v.outPeakR), "OUT",
              std::max(v.outPeakL, v.outPeakR) >= 1.0f ? ctx.theme.alert : ctx.theme.accent);
        char buf[64];
        std::snprintf(buf, sizeof buf, "Limiting %.1f dB",
                      v.limiterGr < 0.05f ? 0.0 : static_cast<double>(v.limiterGr));
        text(canvas, ctx, buf, x + p.px(60.0f), top, p.px(110.0f), p.px(16.0f), 10.5f, 0.6f);
        std::snprintf(buf, sizeof buf, "Latency %d samples", v.latency);
        text(canvas, ctx, buf, x + p.px(60.0f), top + p.px(18.0f), p.px(140.0f), p.px(16.0f), 10.5f, 0.6f);
        std::snprintf(buf, sizeof buf, "= %.1f ms at %.0f kHz", 1000.0 * v.latency / std::max(8000.0, v.sampleRate),
                      std::max(8000.0, v.sampleRate) / 1000.0);
        text(canvas, ctx, buf, x + p.px(60.0f), top + p.px(34.0f), p.px(140.0f), p.px(16.0f), 10.5f, 0.45f);
    };
    p.onTick = [&ctx, last = Key{}.value()]() mutable {
        const auto& v = ctx.model.visuals();
        Key k;
        k(static_cast<double>(v.inPeakL))(static_cast<double>(v.inPeakR))(static_cast<double>(v.outPeakL))(
            static_cast<double>(v.outPeakR))(static_cast<double>(v.limiterGr))(static_cast<double>(v.latency));
        const bool dirty = k.value() != last;
        last = k.value();
        return dirty;
    };
    p.valueAt(ParamId::mix, "MIX", 0, 0);
    p.valueAt(ParamId::output, "OUTPUT", 1, 0);
    p.valueAt(ParamId::subAnchor, "SUB ANCHOR", 0, 1);
    const auto studio = [&ctx] { return choiceOf(ctx, ParamId::mode) == 1; };
    p.valueAt(ParamId::reverse, "REVERSE", 1, 1);
    p.valueAt(ParamId::attackThreshold, "ATTACK THRESHOLD", 0, 2).setRelevant([&ctx, studio] {
        return studio() && flagOf(ctx, ParamId::attackAlign);
    });
    return page;
}

} // namespace lc::ui
