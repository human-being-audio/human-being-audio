// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pictures.h"

#include "played.h"

#include <hba/core/value_text.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>

namespace tg::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Trace;
using Lines = std::array<manifold::Line, manifold::kMaxLines>;

// The bell's frame for the note played: Spiral's seven ratio steps above its floor, or Möbius' four octaves.
struct Bank {
    double floor = 24.0;  // MIDI
    double stepSemi = 12; // one step, in semitones
    double span = 7.0;    // steps
    double centre = 3.0;  // the bell's centre, in steps
    double width = 0.8;
};

Bank bankOf(const Now& n) {
    Bank b;
    const double bellHz = std::clamp(static_cast<double>(n.played[ParamId::bellCenter]),
                                     static_cast<double>(spec(ParamId::bellCenter).min),
                                     static_cast<double>(spec(ParamId::bellCenter).max));
    b.width = static_cast<double>(n.played[ParamId::bellWidth]);
    if (n.mode == Mode::mobius) {
        b.floor = manifold::mobiusFloorMidi(n.rootMidi);
        b.span = manifold::kMobiusCopies;
        b.centre = manifold::mobiusBellCentre(bellHz, b.floor);
        return b;
    }
    b.stepSemi = manifold::ratioSemitones(n.played);
    const auto bank = manifold::spiralBank(n.rootMidi, 0.0, b.stepSemi, std::log2(bellHz), b.width);
    b.floor = bank.floorMidi;
    b.centre = bank.centreSteps;
    return b;
}

} // namespace

hba::kit::Axis spiralAxis(double ratioSemi) {
    return {static_cast<float>(midiToHz(12.0)), static_cast<float>(midiToHz(23.0 + 7.0 * ratioSemi)), true};
}

namespace {
hba::kit::Axis bellAxis(const Now& n) {
    if (n.mode == Mode::mobius) {
        const double floor = manifold::mobiusFloorMidi(n.rootMidi);
        return {static_cast<float>(midiToHz(floor - 1.0)), static_cast<float>(midiToHz(floor + 49.0)), true};
    }
    return spiralAxis(manifold::ratioSemitones(n.played));
}
} // namespace

void bellGraph(Context& ctx, hba::kit::Graph& g, bool compact) {
    g.setInsets(compact ? 6.0f : 26.0f, compact ? 8.0f : 20.0f, compact ? 6.0f : 10.0f, 18.0f);
    g.animate = [&ctx] { return ctx.model.sounding(); };
    const Axis level{0.0f, 1.12f};
    auto bell = std::make_shared<Trace>(), rest = std::make_shared<Trace>(), sub = std::make_shared<Trace>();
    auto lines = std::make_shared<Lines>();
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::mode) * 11.0f + ctx.model.get(ParamId::spiralRatio) * 7.0f +
               ctx.model.get(ParamId::spiralStack) * 3.0f + static_cast<float>(ctx.model.rootMidi()) * 0.37f +
               ctx.model.get(ParamId::subAnchor) * 0.1f + ctx.model.get(ParamId::subCutoff) * 0.01f +
               ctx.model.get(ParamId::spiralDir) * 0.53f;
    };
    g.onPaint = [&ctx, level, bell, rest, sub, lines, compact](visage::Canvas& canvas, hba::kit::Graph& graph) {
        const auto& t = ctx.theme;
        const Now n = manifoldNow(ctx);
        const Axis x = bellAxis(n);
        if (!compact)
            hba::kit::drawCaption(
                canvas, graph,
                n.mode == Mode::copedent ? std::string("BELL  \xc2\xb7  THE COPEDENT'S VOICES PLAY WITHOUT ONE")
                : ctx.model.heldByPad(ParamId::bellWidth)
                    ? std::string("BELL  \xc2\xb7  WIDTH HELD BY THE RISSET WORLD")
                : n.mode == Mode::mobius ? std::string("BELL  \xc2\xb7  FOUR WRAPPED OCTAVES ABOVE THE FLOOR")
                                         : std::string("BELL  \xc2\xb7  SEVEN PARTIALS, A RATIO APART"));
        hba::kit::drawGrid(canvas, graph, x, hba::kit::frequencyLines(x.min, x.max), level, {});
        std::array<float, 220> curve{};
        const auto fill = [&](const Now& at) {
            for (std::size_t i = 0; i < curve.size(); ++i) {
                const double hz = x.value(static_cast<float>(i) / static_cast<float>(curve.size() - 1));
                curve[i] = at.mode == Mode::copedent
                               ? 0.0f
                               : static_cast<float>(manifold::bellGain(at.played, hz, at.rootMidi));
            }
        };
        // The sub-anchor's floor: its weight around 52 Hz through the crossover's low side, as Sub-Anchor sets it.
        std::array<float, 220> floorCurve{};
        for (std::size_t i = 0; i < floorCurve.size(); ++i) {
            const double hz = x.value(static_cast<float>(i) / static_cast<float>(floorCurve.size() - 1));
            floorCurve[i] = static_cast<float>(subFloor(n, hz) * pathAt(n, hz).sub);
        }
        sub->set(floorCurve, level.min, level.max);
        sub->draw(canvas, graph, Trace::Look::shade, 0.0f, 0.55f);
        if (n.mode == Mode::copedent)
            return;
        if (ctx.model.sounding()) { // where the next note will start it, while modulation moves this one
            const Now next = restNow(ctx);
            if (std::abs(next.played[ParamId::bellCenter] - n.played[ParamId::bellCenter]) > 0.5f ||
                std::abs(next.played[ParamId::bellWidth] - n.played[ParamId::bellWidth]) > 1.0e-3f) {
                fill(next);
                rest->set(curve, level.min, level.max);
                rest->draw(canvas, graph, Trace::Look::ghost);
            }
        }
        fill(n);
        bell->set(curve, level.min, level.max);
        bell->draw(canvas, graph, Trace::Look::light, 0.0f);

        // The lines where the engine is: the root voice's on the bell, the chord's other voices beside them with
        // the weight their root partial carries.
        const auto& v = ctx.model.visuals();
        manifold::Position at = positionAlong(n, positionNow(ctx));
        if (ctx.model.sounding()) {
            at.spiralPos = static_cast<double>(v.spiralPos);
            at.mobiusCycle = v.mobiusCycle;
        }
        const int count = manifold::linesAt(n.played, n.matrix, at, n.sampleRate, *lines);
        const SpiralChord chord = spiralChordForStack(n.played.choice(ParamId::spiralStack));
        const float base = graph.toY(0.0f);
        for (int i = 0; i < count; ++i) {
            const auto& line = (*lines)[static_cast<std::size_t>(i)];
            const float ux = x.unit(static_cast<float>(line.hz));
            if (ux < 0.0f || ux > 1.0f || line.level <= 0.0)
                continue;
            const double interval =
                n.mode == Mode::spiral ? chord.intervals[static_cast<std::size_t>(std::clamp(line.voice, 0, 4))] : 0.0;
            const double weight = manifold::bellGain(n.played, line.hz / std::exp2(interval / 12.0), n.rootMidi);
            const float sx = graph.toX(ux), sy = graph.toY(level.unit(static_cast<float>(weight)));
            const unsigned col = line.voice == 0 ? t.accent : voiceColour(line.voice);
            const float alpha = line.voice == 0 ? 0.9f : 0.55f;
            canvas.setColor(hba::ui::colour::withAlpha(col, alpha * 0.35f));
            canvas.rectangle(sx - graph.px(0.5f), sy, std::max(1.0f, graph.px(1.0f)), base - sy);
            const float r = graph.px(line.voice == 0 ? 3.2f : 2.4f);
            canvas.setColor(hba::ui::colour::withAlpha(col, alpha));
            canvas.circle(sx - r, sy - r, 2.0f * r);
        }
    };
    g.describe = [&ctx](visage::Point u) -> std::string {
        const Now n = manifoldNow(ctx);
        const double hz = bellAxis(n).value(u.x);
        const double w = n.mode == Mode::copedent ? 1.0 : manifold::bellGain(n.played, hz, n.rootMidi);
        return hba::core::formatValueText(hz, {hba::core::Unit::hz}) + "  \xc2\xb7  bell " +
               (w > 1.0e-6 ? hba::core::formatValueText(20.0 * std::log10(w), {hba::core::Unit::dB})
                           : std::string("silent"));
    };

    // The peak: Bell Center where the engine places it for the note (the ring where the next note starts, the dot where
    // it plays now). A drag stores the Bell Center that puts the peak under the pointer, through the routes.
    auto peak = hba::kit::handleX(ctx.model, "Bell", ParamId::bellCenter);
    peak.place = [&ctx, level](bool played) {
        const Now n = handleNow(ctx, played);
        const Bank b = bankOf(n);
        const double hz = midiToHz(b.floor + b.centre * b.stepSemi);
        return visage::Point{bellAxis(n).unit(static_cast<float>(hz)),
                             level.unit(static_cast<float>(manifold::bellWeight(b.centre, b.span, b.centre, b.width)))};
    };
    peak.pick = [&ctx](visage::Point u) {
        const Now n = restNow(ctx);
        const double pointerHz = bellAxis(n).value(u.x);
        // Möbius' peak is Bell Center itself; the Spiral's moves with the root.
        const double target = n.mode == Mode::spiral ? bellCenterForPeak(n.played, n.rootMidi, pointerHz) : pointerHz;
        ctx.model.set(ParamId::bellCenter, storeThroughRoutes(ctx, ParamId::bellCenter, target));
    };
    g.addHandle(std::move(peak));

    // The shoulder, a standard deviation from the peak: Bell Width.
    auto shoulder = hba::kit::handleX(ctx.model, "Width", ParamId::bellWidth);
    shoulder.place = [&ctx, level](bool played) {
        const Now n = handleNow(ctx, played);
        const Bank b = bankOf(n);
        const double sigma = 0.65 + std::clamp(b.width, 0.15, 1.0) * 2.25;
        // On the side of the peak where the shoulder stands higher (the bank's ends pull the other down).
        const double right = std::min(b.centre + sigma, b.span), left = std::max(b.centre - sigma, 0.0);
        const double at = manifold::bellWeight(right, b.span, b.centre, b.width) >=
                                  manifold::bellWeight(left, b.span, b.centre, b.width)
                              ? right
                              : left;
        const double hz = midiToHz(b.floor + at * b.stepSemi);
        return visage::Point{bellAxis(n).unit(static_cast<float>(hz)),
                             level.unit(static_cast<float>(manifold::bellWeight(at, b.span, b.centre, b.width)))};
    };
    shoulder.pick = [&ctx](visage::Point u) {
        const Now n = restNow(ctx);
        const Bank b = bankOf(n);
        const double steps = (hzToMidi(bellAxis(n).value(u.x)) - b.floor) / b.stepSemi;
        const double width = std::clamp((std::abs(steps - b.centre) - 0.65) / 2.25, 0.0, 1.0);
        ctx.model.set(ParamId::bellWidth, storeThroughRoutes(ctx, ParamId::bellWidth, width));
    };
    g.addHandle(std::move(shoulder));
}

} // namespace tg::ui
