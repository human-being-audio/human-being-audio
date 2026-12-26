// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sb/anatomy.h"
#include "sb/engine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <span>
#include <vector>

namespace sb {

namespace {
constexpr int kBlock = 64;
constexpr int kPhases = 16;
constexpr double kStepMs = 0.1;
constexpr double kMostShellMs = 3.2;
constexpr double kMostWireMs = 2.0;
// Points of Lock a layer's whole search range must be worth: of two alignments that read alike, the earlier.
constexpr double kShellLateness = 1.5;
constexpr double kWireLateness = 2.0;
// The lock meter hears no layer below this.
constexpr double kSilent = 1.0e-8;

using Signal = std::vector<double>;

// The correlation of `a` with `b`, each that many samples late.
double dot(const Signal& a, int lateA, const Signal& b, int lateB) {
    double sum = 0.0;
    for (std::size_t i = static_cast<std::size_t>(std::max(lateA, lateB)); i < a.size(); ++i)
        sum += a[i - static_cast<std::size_t>(lateA)] * b[i - static_cast<std::size_t>(lateB)];
    return sum;
}

// Where a layer may play, and the parameters that put it there.
struct Candidate {
    int late = 0; // samples
    double sign = 1.0;
    float offsetMs = 0.0f;
    bool invert = false;
    double penalty = 0.0;
};

struct Layer {
    ParamId offset, invert;
    double mostMs, lateness;
};
constexpr Layer kShellLayer{ParamId::shellOffsetMs, ParamId::shellInvert, kMostShellMs, kShellLateness};
constexpr Layer kWireLayer{ParamId::wireOffsetMs, ParamId::wireInvert, kMostWireMs, kWireLateness};

// `routed`: what the layer's routes add to its offset, in ms.
std::vector<Candidate> candidatesFor(const Layer& layer, const Params& params, double routed, bool silent, double sr) {
    std::vector<Candidate> out;
    const auto range = spec(layer.offset);
    const int steps = static_cast<int>(std::lround(layer.mostMs / kStepMs));
    for (int k = 0; !silent && k <= steps; ++k) {
        const int late = static_cast<int>(std::lround(k * kStepMs * 0.001 * sr));
        const auto offset = static_cast<float>(late * 1000.0 / sr - routed);
        if (offset < range.min || offset > range.max)
            continue;
        for (const bool invert : {false, true})
            out.push_back({late, invert ? -1.0 : 1.0, offset, invert, layer.lateness * k / steps});
    }
    if (out.empty())
        out.push_back({0, 1.0, params.real(layer.offset), params.flag(layer.invert), 0.0});
    return out;
}

ModRoutes without(ModRoutes routes, std::initializer_list<ParamId> ids) {
    for (auto& route : routes)
        for (const auto id : ids)
            if (route.active() && route.dest == destOf(id))
                route = {};
    return routes;
}
} // namespace

AlignResult solveAutoAlign(const Params& params, const ModRoutes& routes, const ModCurves& curves, float wheel,
                           double sampleRate) {
    const double sr = sampleRate > 8000.0 ? sampleRate : 48000.0;
    Params heard = params;
    heard.set(ParamId::humanize, 0.0f);
    heard.set(ParamId::layerSolo, 0.0f);
    heard.set(ParamId::bypass, 0.0f);

    // One engine for every render, reset between them: each fresh one zero-fills ~450 KB.
    auto engine = std::make_unique<Engine>();
    engine->prepare(sr, kBlock, 2);
    engine->setCurves(curves);
    std::array<float, kBlock> left{}, right{};
    const int window = engine->lockWindowSamples();
    std::vector<std::array<double, 3>> captured(static_cast<std::size_t>(window));
    engine->captureLockLayers(captured);
    // A full hit's first samples: its Lock, and what `captured` holds of it.
    const auto strike = [&](const Params& p) {
        engine->reset();
        engine->setModWheel(wheel);
        engine->process(p, nullptr, nullptr, 0);
        engine->trigger(Articulation::main, kShownVelocity, 1.0f);
        for (int done = 0; done < window; done += kBlock)
            engine->process(p, left.data(), right.data(), kBlock);
        return engine->telemetry().phaseLockPct;
    };
    // One layer of the last hit as the lock meter filters it.
    const double alpha = 1.0 - std::exp(-hba::dsp::kTwoPi * 700.0 / sr);
    const auto filtered = [&](std::size_t layer) {
        Signal out(captured.size());
        double low = 0.0;
        for (std::size_t i = 0; i < out.size(); ++i)
            out[i] = low += alpha * (captured[i][layer] - low);
        return out;
    };

    const ModRoutes played = without(routes, {ParamId::humanize});
    engine->setRoutes(played);
    AlignResult res;
    res.bodyPhaseDeg = params.real(ParamId::bodyPhase);
    res.shellOffsetMs = params.real(ParamId::shellOffsetMs);
    res.shellInvert = params.flag(ParamId::shellInvert);
    res.wireOffsetMs = params.real(ParamId::wireOffsetMs);
    res.wireInvert = params.flag(ParamId::wireInvert);
    res.beforeLockPct = res.afterLockPct = strike(heard);
    const auto routed = [&](ParamId id) {
        return static_cast<double>(engine->telemetry().played[static_cast<std::size_t>(id)] - params.real(id));
    };
    const double shellRouted = routed(ParamId::shellOffsetMs), wireRouted = routed(ParamId::wireOffsetMs);

    // The layers with nothing late or inverted: the search moves them itself.
    Params bare = heard;
    for (const auto id : {ParamId::shellOffsetMs, ParamId::shellInvert, ParamId::wireOffsetMs, ParamId::wireInvert})
        bare.set(id, 0.0f);
    engine->setRoutes(without(played, {ParamId::shellOffsetMs, ParamId::wireOffsetMs}));
    strike(bare);
    const Signal shell = filtered(1), wire = filtered(2);
    const auto shells = candidatesFor(kShellLayer, params, shellRouted, dot(shell, 0, shell, 0) <= kSilent, sr);
    const auto wires = candidatesFor(kWireLayer, params, wireRouted, dot(wire, 0, wire, 0) <= kSilent, sr);

    // The energy of every pair of the other two layers' sum. The body's phase hardly moves either (the wire's buzz).
    std::vector<double> otherEnergy;
    for (const auto& s : shells) {
        const double shellEnergy = dot(shell, s.late, shell, s.late);
        for (const auto& w : wires)
            otherEnergy.push_back(shellEnergy + dot(wire, w.late, wire, w.late) +
                                  2.0 * s.sign * w.sign * dot(shell, s.late, wire, w.late));
    }

    AlignResult best = res;
    double bestScore = -1.0;
    std::vector<double> withShell(shells.size()), withWire(wires.size());
    for (int phase = 0; phase < kPhases; ++phase) {
        const float degrees = static_cast<float>(phase) * (360.0f / kPhases);
        bare.set(ParamId::bodyPhase, degrees);
        strike(bare);
        const Signal body = filtered(0);
        const double bodyEnergy = dot(body, 0, body, 0);
        if (bodyEnergy <= kSilent)
            continue;
        for (std::size_t s = 0; s < shells.size(); ++s)
            withShell[s] = shells[s].sign * dot(body, 0, shell, shells[s].late);
        for (std::size_t w = 0; w < wires.size(); ++w)
            withWire[w] = wires[w].sign * dot(body, 0, wire, wires[w].late);
        for (std::size_t s = 0; s < shells.size(); ++s)
            for (std::size_t w = 0; w < wires.size(); ++w) {
                const double other = otherEnergy[s * wires.size() + w];
                if (other <= kSilent)
                    continue;
                const double score = 50.0 + 50.0 * (withShell[s] + withWire[w]) / std::sqrt(bodyEnergy * other) -
                                     shells[s].penalty - wires[w].penalty;
                if (score > bestScore) {
                    bestScore = score;
                    best.bodyPhaseDeg = degrees;
                    best.shellOffsetMs = shells[s].offsetMs;
                    best.shellInvert = shells[s].invert;
                    best.wireOffsetMs = wires[w].offsetMs;
                    best.wireInvert = wires[w].invert;
                }
            }
    }

    // What the search found, read by the meter itself.
    heard.set(ParamId::bodyPhase, best.bodyPhaseDeg);
    heard.set(ParamId::shellOffsetMs, best.shellOffsetMs);
    heard.set(ParamId::shellInvert, best.shellInvert ? 1.0f : 0.0f);
    heard.set(ParamId::wireOffsetMs, best.wireOffsetMs);
    heard.set(ParamId::wireInvert, best.wireInvert ? 1.0f : 0.0f);
    engine->setRoutes(played);
    best.afterLockPct = strike(heard);
    return best.afterLockPct > res.beforeLockPct ? best : res;
}

} // namespace sb
